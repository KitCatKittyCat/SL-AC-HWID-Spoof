#include "../shared/hwid_derive.h"

#define SPOOF_TAG 'pShW'

typedef struct _SPOOF_DEV {
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Lower;
    char           Serial[HWID_SERIAL_MAX];
} SPOOF_DEV, *PSPOOF_DEV;

static PDRIVER_OBJECT g_drv;

static NTSTATUS SpoofPass(PDEVICE_OBJECT dev, PIRP irp);
static NTSTATUS SpoofCtl(PDEVICE_OBJECT dev, PIRP irp);

static NTSTATUS QuerySerial(PDEVICE_OBJECT pdo, char* out, size_t cap) {
    KEVENT ev;
    STORAGE_PROPERTY_QUERY q;
    IO_STATUS_BLOCK iosb;
    PIRP irp;
    NTSTATUS st;
    ULONG size = 1024;
    PUCHAR buf;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    RtlZeroMemory(&q, sizeof(q));
    q.PropertyId = StorageDeviceProperty;
    q.QueryType  = PropertyStandardQuery;

    buf = ExAllocatePoolWithTag(NonPagedPoolNx, size, SPOOF_TAG);
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;

    irp = IoBuildDeviceIoControlRequest(IOCTL_STORAGE_QUERY_PROPERTY, pdo,
            &q, sizeof(q), buf, size, FALSE, &ev, &iosb);
    if (!irp) { ExFreePoolWithTag(buf, SPOOF_TAG); return STATUS_INSUFFICIENT_RESOURCES; }

    st = IoCallDriver(pdo, irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        st = iosb.Status;
    }
    if (st == STATUS_BUFFER_OVERFLOW || NT_SUCCESS(st)) {
        PSTORAGE_DEVICE_DESCRIPTOR d = (PSTORAGE_DEVICE_DESCRIPTOR)buf;
        if (d->SerialNumberOffset && d->SerialNumberOffset < size) {
            RtlStringCchCopyA(out, cap, (PCHAR)buf + d->SerialNumberOffset);
            st = STATUS_SUCCESS;
        } else {
            st = STATUS_NOT_FOUND;
        }
    }
    ExFreePoolWithTag(buf, SPOOF_TAG);
    return st;
}

static NTSTATUS SpoofAddDevice(PDRIVER_OBJECT drv, PDEVICE_OBJECT pdo) {
    PDEVICE_OBJECT fdo = NULL;
    PSPOOF_DEV e;
    NTSTATUS st;
    WCHAR name[256];
    char orig[HWID_SERIAL_MAX];

    st = IoCreateDevice(drv, sizeof(SPOOF_DEV), NULL, pdo->DeviceType, pdo->Characteristics, FALSE, &fdo);
    if (!NT_SUCCESS(st)) return st;

    e = (PSPOOF_DEV)fdo->DeviceExtension;
    e->Self = fdo;

    HwidEnsureSeed();
    if (g_hwidSeed) {
        if (NT_SUCCESS(IoGetDeviceProperty(pdo, DevicePropertyPhysicalDeviceObjectName,
                                           sizeof(name), name, NULL))) {
            HWID_RNG r = HwidStreamW(g_hwidSeed, name);
            if (NT_SUCCESS(QuerySerial(pdo, orig, sizeof(orig))) && orig[0])
                HwidDeriveSerial(orig, &r, e->Serial, sizeof(e->Serial));
        }
    }

    e->Lower = IoAttachDeviceToDeviceStack(fdo, pdo);
    if (!e->Lower) { IoDeleteDevice(fdo); return STATUS_NO_SUCH_DEVICE; }

    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    fdo->Flags |= (e->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE));
    return STATUS_SUCCESS;
}

static NTSTATUS SpoofComplete(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx) {
    PSPOOF_DEV e = (PSPOOF_DEV)dev->DeviceExtension;
    PIO_STACK_LOCATION s;
    ULONG code, inLen, outLen, room;

    UNREFERENCED_PARAMETER(ctx);
    if (irp->PendingReturned) IoMarkIrpPending(irp);
    if (!NT_SUCCESS(irp->IoStatus.Status) || !e->Serial[0]) return STATUS_CONTINUE_COMPLETION;

    s = IoGetCurrentIrpStackLocation(irp);
    code   = s->Parameters.DeviceIoControl.IoControlCode;
    inLen  = s->Parameters.DeviceIoControl.InputBufferLength;
    outLen = s->Parameters.DeviceIoControl.OutputBufferLength;

    switch (code) {
    case IOCTL_STORAGE_QUERY_PROPERTY: {
        PVOID b = irp->AssociatedIrp.SystemBuffer;
        PSTORAGE_DEVICE_DESCRIPTOR d;
        if (!b || outLen < sizeof(STORAGE_DEVICE_DESCRIPTOR)) break;
        if (((PSTORAGE_PROPERTY_QUERY)b)->PropertyId != StorageDeviceProperty) break;
        if (((PSTORAGE_PROPERTY_QUERY)b)->QueryType != PropertyStandardQuery) break;
        d = (PSTORAGE_DEVICE_DESCRIPTOR)b;
        if (!d->SerialNumberOffset || d->SerialNumberOffset >= outLen) break;
        room = outLen - d->SerialNumberOffset;
        if (room < (ULONG)HwidStrLen(e->Serial) + 1) break;
        RtlStringCchCopyA((PCHAR)b + d->SerialNumberOffset, room, e->Serial);
        break;
    }
    case IOCTL_ATA_PASS_THROUGH_DIRECT:
    case IOCTL_ATA_PASS_THROUGH: {
        PVOID b = irp->AssociatedIrp.SystemBuffer;
        PATA_PASS_THROUGH_EX a;
        PUCHAR data = NULL;
        if (!b) break;
        a = (PATA_PASS_THROUGH_EX)b;
        if (a->Cdb[0] != 0xEC) break;
        if (code == IOCTL_ATA_PASS_THROUGH_DIRECT) {
            if (!irp->MdlAddress || MmGetMdlByteCount(irp->MdlAddress) < 512) break;
            data = (PUCHAR)MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority);
        } else if (a->DataBufferOffset && a->DataBufferOffset + 512 <= inLen) {
            data = (PUCHAR)b + a->DataBufferOffset;
        }
        if (!data) break;
        HwidAtaString(data + 20, e->Serial, 20);
        break;
    }
    case IOCTL_SMART_RECEIVE_DRIVE_DATA: {
        PUCHAR b = (PUCHAR)irp->AssociatedIrp.SystemBuffer;
        if (!b || outLen < 40) break;
        HwidAtaString(b, e->Serial, 20);
        break;
    }
    }
    return STATUS_CONTINUE_COMPLETION;
}

static NTSTATUS SpoofPass(PDEVICE_OBJECT dev, PIRP irp) {
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(((PSPOOF_DEV)dev->DeviceExtension)->Lower, irp);
}

static NTSTATUS SpoofCtl(PDEVICE_OBJECT dev, PIRP irp) {
    HwidEnsureSeed();
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, SpoofComplete, NULL, TRUE, TRUE, TRUE);
    return IoCallDriver(((PSPOOF_DEV)dev->DeviceExtension)->Lower, irp);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING reg) {
    ULONG i;
    UNREFERENCED_PARAMETER(reg);
    g_drv = drv;
    drv->DriverExtension->AddDevice = SpoofAddDevice;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) drv->MajorFunction[i] = SpoofPass;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = SpoofCtl;
    HwidEnsureSeed();
    return STATUS_SUCCESS;
}