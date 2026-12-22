#include "../shared/hwid_derive.h"
#include <fltkernel.h>

#define VOL_TAG 'vVhW'

typedef struct _VOL_CTX { UINT32 Serial; } VOL_CTX, *PVOL_CTX;

static PFLT_FILTER g_filter;

static NTSTATUS VolInstanceSetup(PFLT_VOLUME vol, FLT_INSTANCE_SETUP_FLAGS f,
                                 DEVICE_TYPE t, FLT_FILESYSTEM_TYPE fst, PFLT_INSTANCE inst) {
    PVOL_CTX ctx = NULL;
    UNICODE_STRING name = {0};

    UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(t);
    UNREFERENCED_PARAMETER(fst); UNREFERENCED_PARAMETER(inst);

    HwidEnsureSeed();
    if (!g_hwidSeed) return STATUS_SUCCESS;

    if (!NT_SUCCESS(FltAllocateContext(g_filter, FLT_VOLUME_CONTEXT,
                                       sizeof(VOL_CTX), NonPagedPoolNx, &ctx)))
        return STATUS_SUCCESS;

    if (NT_SUCCESS(FltGetVolumeName(vol, NULL, &name))) {
        ctx->Serial = HwidDeriveVolumeSerial(g_hwidSeed, name.Buffer);
        ExFreePool(name.Buffer);
    } else {
        ctx->Serial = HwidDeriveVolumeSerial(g_hwidSeed, L"\\??\\C:");
    }

    FltSetVolumeContext(vol, FLT_SET_CONTEXT_KEEP_IF_EXISTS, ctx, NULL);
    FltReleaseContext(ctx);
    return STATUS_SUCCESS;
}

static VOID VolTeardownStart(PFLT_VOLUME vol, PFLT_INSTANCE inst) {
    PFLT_CONTEXT c = NULL;
    UNREFERENCED_PARAMETER(inst);
    if (NT_SUCCESS(FltGetVolumeContext(vol, &c, NULL))) {
        FltReleaseContext(c);
        FltDeleteVolumeContext(g_filter, &c, NULL);
    }
}

static FLT_PREOP_CALLBACK_STATUS VolPreQuery(PFLT_CALLBACK_DATA d, PFLT_RELATED_OBJECTS o, PVOID* ctx) {
    UNREFERENCED_PARAMETER(o);
    *ctx = NULL;
    if (d->Iopb->Parameters.QueryVolume.FsInformationClass != FileFsVolumeInformation)
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    return FLT_PREOP_SUCCESS_WITH_CALLBACK;
}

static FLT_POSTOP_CALLBACK_STATUS VolPostQuery(PFLT_CALLBACK_DATA d, PFLT_RELATED_OBJECTS o,
                                               PVOID ctx, FLT_POST_OPERATION_FLAGS f) {
    PFILE_FS_VOLUME_INFORMATION vi;
    PVOL_CTX vc = NULL;

    UNREFERENCED_PARAMETER(ctx);
    if (f & FLTFL_POST_OPERATION_DRAINING) return FLT_POSTOP_FINISHED_PROCESSING;
    if (!NT_SUCCESS(d->IoStatus.Status)) return FLT_POSTOP_FINISHED_PROCESSING;

    vi = (PFILE_FS_VOLUME_INFORMATION)d->Iopb->Parameters.QueryVolume.Buffer;
    if (!vi || d->IoStatus.Information <
        FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel) + sizeof(WCHAR))
        return FLT_POSTOP_FINISHED_PROCESSING;

    if (!NT_SUCCESS(FltGetVolumeContext(o->Volume, &vc, NULL)))
        return FLT_POSTOP_FINISHED_PROCESSING;
    if (vc && vc->Serial) vi->VolumeSerialNumber = vc->Serial;
    FltReleaseContext(vc);
    return FLT_POSTOP_FINISHED_PROCESSING;
}

static const FLT_CONTEXT_REGISTRATION ctxReg[] = {
    { FLT_VOLUME_CONTEXT, 0, NULL, sizeof(VOL_CTX), VOL_TAG, NULL, NULL, NULL, FLT_CONTEXT_END },
    { FLT_CONTEXT_END }
};

static const FLT_OPERATION_REGISTRATION ops[] = {
    { IRP_MJ_QUERY_VOLUME_INFORMATION, 0, VolPreQuery, VolPostQuery },
    { IRP_MJ_OPERATION_END }
};

static NTSTATUS VolUnload(FLT_FILTER_UNLOAD_FLAGS f) {
    UNREFERENCED_PARAMETER(f);
    FltUnregisterFilter(g_filter);
    return STATUS_SUCCESS;
}

static const FLT_REGISTRATION reg = {
    sizeof(FLT_REGISTRATION), FLT_REGISTRATION_VERSION,
    0, ctxReg, ops,
    VolUnload, VolInstanceSetup, NULL, VolTeardownStart, NULL,
    NULL, NULL
};

NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING r) {
    NTSTATUS st;
    UNREFERENCED_PARAMETER(r);
    HwidEnsureSeed();
    st = FltRegisterFilter(drv, &reg, &g_filter);
    if (!NT_SUCCESS(st)) return st;
    return FltStartFiltering(g_filter);
}