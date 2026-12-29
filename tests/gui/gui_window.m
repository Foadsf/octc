% Opens a real, visible window through the platform backend (Win32, X11 or Cocoa),
% draws into it, resizes it and closes it again. Prints "PASS: gui_window".
fig = figure ("Name", "octc window test", "NumberTitle", "off", "Position", [120 120 480 320]);
plot (1:10, (1:10) .^ 2, "-o");
title ("visible window");
uicontrol ("Style", "pushbutton", "String", "OK", "Position", [10 10 70 26]);
drawnow ();
pause (0.3);
% a size set by the program calls SizeChangedFcn once, when events are next processed
global sizes = {};
function on_size (h, evt)
  global sizes;
  sizes{end+1} = get (h, "Position")(3:4);
endfunction
set (fig, "SizeChangedFcn", @on_size);
set (fig, "Position", [140 140 520 360]);
drawnow ();
pos = get (fig, "Position");
assert (pos(3:4), [520 360]);
pause (0.3);
assert (numel (sizes) >= 1 && isequal (sizes{end}, [520 360]));
set (fig, "Position", [160 160 520 360]);
n = numel (sizes);
pause (0.3);
assert (numel (sizes), n);
if (ispc ())
  % while a command runs the window still answers messages (it would hang a screen capture otherwise)
  code = ['Add-Type -Name U -Namespace W -MemberDefinition ''[DllImport(\"user32.dll\")] public static extern IntPtr FindWindow(string c, string t);' ...
          ' [DllImport(\"user32.dll\")] public static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, IntPtr l, uint f, uint t, out IntPtr r);'';' ...
          ' $r = [IntPtr]::Zero; $h = [W.U]::FindWindow([NullString]::Value, ''octc window test'');' ...
          ' [int64][W.U]::SendMessageTimeout($h, 0, [IntPtr]::Zero, [IntPtr]::Zero, 0, 5000, [ref]$r)'];
  [st, out] = system (['powershell -NoProfile -Command "' code '"']);
  assert (st, 0);
  assert (strtrim (out), '1');
end
close (fig);
assert (! ishandle (fig));
disp ("PASS: gui_window");
