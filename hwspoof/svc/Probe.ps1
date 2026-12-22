$src = @'
using System; using System.Text; using System.Runtime.InteropServices;
public static class P {
  [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
  public static extern IntPtr CreateFileW(string n,uint a,uint s,IntPtr sa,uint d,uint f,IntPtr t);
  [DllImport("kernel32.dll", SetLastError=true)]
  public static extern bool DeviceIoControl(IntPtr h,uint c,byte[] i,int il,byte[] o,int ol,out int r,IntPtr ov);
  [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);
  [DllImport("kernel32.dll", CharSet=CharSet.Unicode)]
  public static extern bool GetVolumeInformationW(string r,StringBuilder l,int ll,out uint sn,out uint ml,out uint fl,StringBuilder fs,int fl2);
  public static string Raw(int idx){
    var h=CreateFileW(@"\\.\PhysicalDrive"+idx,0,3,IntPtr.Zero,3,0,IntPtr.Zero);
    if(h==(IntPtr)(-1)) return "OPEN_FAIL";
    var ib=new byte[12]; var ob=new byte[1024];
    if(!DeviceIoControl(h,0x002D1400,ib,12,ob,ob.Length,out _,IntPtr.Zero)){CloseHandle(h);return "IOCTL_FAIL";}
    CloseHandle(h);
    int off=BitConverter.ToInt32(ob,24);
    if(off<=0||off>=ob.Length) return "NONE";
    int e=Array.IndexOf(ob,(byte)0,off); if(e<0) e=ob.Length;
    return Encoding.ASCII.GetString(ob,off,e-off);
  }
  public static string Vol(string r){
    uint sn,ml,fl; var sb=new StringBuilder(32);
    if(!GetVolumeInformationW(r,new StringBuilder(64),64,out sn,out ml,out fl,sb,32)) return "FAIL";
    return sn.ToString("X8");
  }
}
'@
Add-Type -TypeDefinition $src

"MachineGuid : " + (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Cryptography').MachineGuid
"CPU         : " + (Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0').ProcessorNameString
"ProductId   : " + (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion').ProductId
"WMI disk0   : " + (Get-CimInstance Win32_DiskDrive | Select-Object -First 1).SerialNumber
"RAW disk0   : " + [P]::Raw(0)
"WMI baseboard: " + (Get-CimInstance Win32_BaseBoard).SerialNumber
"C: volser   : " + [P]::Vol('C:\')
Get-NetAdapter | ForEach-Object { "MAC $($_.Name) : $($_.MacAddress)" }