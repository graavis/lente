# Lists the visible windows of a process with the texts in them: windows.ps1 <process id>
# Loaded without an id, it gives [W]::No(id), which answers No to REAPER's question about an audio device.
Add-Type @'
using System; using System.Text; using System.Runtime.InteropServices;
public static class W {
  delegate bool F(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(F f, IntPtr l); [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, F f, IntPtr l);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h); [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  static string Text(IntPtr h) { var s = new StringBuilder(300); GetWindowText(h, s, 300); return s.ToString(); }
  public static void No(int id) { EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == id && IsWindowVisible(h)) EnumChildWindows(h, (c, m) => { if (Text(c).Replace("&", "") == "No") PostMessage(c, 0xF5, IntPtr.Zero, IntPtr.Zero); return true; }, IntPtr.Zero); return true; }, IntPtr.Zero); }
  public static void List(uint id) { EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == id && IsWindowVisible(h)) { Console.WriteLine("window: " + Text(h)); EnumChildWindows(h, (c, m) => { var t = Text(c); if (t != "") Console.WriteLine("    " + t); return true; }, IntPtr.Zero); } return true; }, IntPtr.Zero); }
}
'@
if ($args) { [W]::List([uint32]$args[0]) }
