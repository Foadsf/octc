% Opens a real, visible window through the platform backend (Win32, X11 or Cocoa),
% draws into it, resizes it and closes it again. Prints "PASS: gui_window".
fig = figure ("Name", "octc window test", "NumberTitle", "off", "Position", [120 120 480 320]);
plot (1:10, (1:10) .^ 2, "-o");
title ("visible window");
uicontrol ("Style", "pushbutton", "String", "OK", "Position", [10 10 70 26]);
drawnow ();
pause (0.3);
set (fig, "Position", [140 140 520 360]);
drawnow ();
pos = get (fig, "Position");
assert (pos(3:4), [520 360]);
close (fig);
assert (! ishandle (fig));
disp ("PASS: gui_window");
