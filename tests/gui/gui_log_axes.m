% Limits, minor grid and minor ticks of logarithmic axes, and legends with Interpreter "none".
% The values are GNU Octave's. Prints "PASS: gui_log_axes".
function check (ax, xl, yl, grids, minor, ticks)
  drawnow ();
  assert (get (ax, "XLim"), xl, 1e-12);
  assert (get (ax, "YLim"), yl, 1e-9);
  assert ({get(ax, "XGrid"), get(ax, "YGrid")}, grids);
  assert ({get(ax, "XMinorGrid"), get(ax, "YMinorGrid")}, minor);
  assert ({get(ax, "XMinorTick"), get(ax, "YMinorTick")}, ticks);
endfunction
on = {"on", "on"}; off = {"off", "off"};
x = [0.0003 0.002 0.04]; y = [7 300 45000];
f = figure ("Position", [100 100 500 400]);
ax = axes ();
loglog (ax, x, y);
check (ax, [1e-4 0.1], [1 1e5], off, off, on);
assert (log10 (get (ax, "XTick")), -4:-1, 1e-12);
grid (ax, "on");    check (ax, [1e-4 0.1], [1 1e5], on, on, on);
grid (ax, "off");   check (ax, [1e-4 0.1], [1 1e5], off, off, on);
grid (ax, "minor"); check (ax, [1e-4 0.1], [1 1e5], off, on, on);
grid (ax, "minor"); check (ax, [1e-4 0.1], [1 1e5], off, off, on);
axis (ax, "tight"); check (ax, [3e-4 0.04], [7 45000], off, off, on);
assert (log10 (get (ax, "XTick")), [-3 -2], 1e-12);

clf (f); ax = axes ();
semilogx (ax, x, y);
grid (ax, "on");
check (ax, [1e-4 0.1], [0 50000], on, {"on", "off"}, {"on", "off"});

clf (f); ax = axes ();
plot (ax, x, y);
set (ax, "XScale", "log", "YScale", "log");
check (ax, [1e-4 0.1], [1 1e5], off, off, off);
axis (ax, "tight");
check (ax, [3e-4 0.04], [7 45000], off, off, off);

% a legend with Interpreter "none" shows its text as it is: the picture of one whose TeX is escaped
clf (f); ax = axes ();
h = plot (ax, 1:3);
png = [tempname() ".png"];
function im = shot (f, png)
  print (f, png, "-dpng");
  im = imread (png);
  delete (png);
endfunction
legend (ax, h, {'a_b^c'}, "Interpreter", "none");
literal = shot (f, png);
legend (ax, h, {'a\_b\^c'}, "Interpreter", "tex");
escaped = shot (f, png);
legend (ax, h, {'a_b^c'}, "Interpreter", "tex");
tex = shot (f, png);
assert (isequal (literal, escaped));
assert (! isequal (literal, tex));
close (f);
disp ("PASS: gui_log_axes");
