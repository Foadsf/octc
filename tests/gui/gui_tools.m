% The mouse tools behind the toolbar and the functions zoom, pan and rotate3d. The part with mouse events
% uses octc's hidden __gui_inject__ hook and is skipped in Octave. Prints "PASS: gui_tools".
f = figure ('Visible', 'off', 'Position', [100 100 400 300]);
a = axes ('Units', 'pixels', 'Position', [100 100 200 100]);
plot (a, 0:10, 0:10); set (a, 'XLim', [0 10], 'YLim', [0 20]);
near = @(x, y) all (abs (x(:) - y(:)) < 1e-6);
mode = @() get (f, '__mouse_mode__');

% ---- the functions
assert (mode (), 'none');
pan on; assert (mode (), 'pan');
pan off; assert (mode (), 'none');
rotate3d; assert (mode (), 'rotate'); rotate3d; assert (mode (), 'none');
pan (f, 'on'); assert (mode (), 'pan'); rotate3d on; assert (mode (), 'rotate'); rotate3d off;
drawnow ();
zoom (2);
assert (near (get (a, 'XLim'), [2.5 7.5]) && near (get (a, 'YLim'), [5 15]));
zoom (0.5);
assert (near (get (a, 'XLim'), [0 10]) && near (get (a, 'YLim'), [0 20]));
function fails (msg, varargin)
  try, feval (varargin{:}); ok = false; catch e, ok = ! isempty (strfind (e.message, msg)); end
  assert (ok);
end
fails ("unrecognized OPTION 'sideways'", 'zoom', 'sideways');
fails ("unrecognized OPTION 'sideways'", 'pan', 'sideways');
fails ('invalid figure handle', 'rotate3d', 12345, 'on');
fails ('must be greater than 0', 'zoom', 0);

global hits; hits = 0;
function count (varargin), global hits; hits++; end

if exist ('__gui_inject__')
  down = @(x, y, varargin) __gui_inject__ (f, 'mousedown', x, y, varargin{:});
  move = @(x, y) __gui_inject__ (f, 'mousemove', x, y);
  up = @(x, y, varargin) __gui_inject__ (f, 'mouseup', x, y, varargin{:});
  xl = @() get (a, 'XLim'); yl = @() get (a, 'YLim');
  % the axes covers x 100..300 and y 100..200 of the figure, y counted from the top
  set (a, 'ButtonDownFcn', @count);
  down (150, 150); up (150, 150); assert (hits, 1);
  % pan: the data follow the pointer
  pan on
  down (150, 150); move (170, 160); up (190, 160);
  assert (near (xl (), [-2 8]) && near (yl (), [2 22]));
  assert (hits, 1);                               % a tool keeps the click to itself
  down (150, 150); up (150, 150);
  down (150, 150, 1, 2); up (150, 150);           % double click: back to the start
  assert (near (xl (), [0 10]) && near (yl (), [0 20]));
  pan xon
  down (150, 150); up (170, 180); assert (near (xl (), [-1 9]) && near (yl (), [0 20]));
  down (150, 150, 1, 2); up (150, 150); pan off
  % zoom: a rectangle, a click, the right button, the wheel
  zoom on; assert (mode (), 'zoom in');
  down (120, 120); move (180, 160); up (220, 170);
  assert (near (xl (), [1 6]) && near (yl (), [6 16]));
  zoom out
  assert (near (xl (), [0 10]) && near (yl (), [0 20]));
  down (150, 175); up (150, 175);                 % keeps the point under the pointer
  assert (near (xl (), [1.25 6.25]) && near (yl (), [2.5 12.5]));
  down (150, 175, 3); up (150, 175, 3);
  assert (near (xl (), [0 10]) && near (yl (), [0 20]));
  __gui_inject__ (f, 'wheel', 200, 150, 1);
  assert (near (diff (xl ()), 8) && near (mean (xl ()), 5));
  zoom out
  % reversed and logarithmic axes
  set (a, 'XScale', 'log', 'XLim', [1 100], 'YDir', 'reverse'); drawnow ();
  down (200, 125); up (200, 125);
  assert (near (log10 (xl ()), [0.5 1.5]) && near (yl (), [2.5 12.5]));
  zoom out
  assert (near (xl (), [1 100]) && near (yl (), [0 20]));
  set (a, 'XScale', 'linear', 'YDir', 'normal');
  % limits the program sets after zooming are the new start
  down (200, 150); up (200, 150);
  set (a, 'XLim', [3 5]); zoom out; assert (near (xl (), [3 5]));
  % automatic limits stay automatic after a reset
  cla (a); plot (a, 1:4); drawnow (); x0 = xl ();
  down (200, 150); up (200, 150); assert (get (a, 'XLimMode'), 'manual');
  zoom out; assert (get (a, 'XLimMode'), 'auto'); assert (near (xl (), x0));
  zoom off; assert (mode (), 'none');
  % rotate: half a turn across the axes; a flat plot stays flat
  rotate3d on
  down (150, 150); up (250, 150); assert (near (get (a, 'View'), [0 90]));
  [X, Y] = meshgrid (1:12); surf (a, X, Y, sin (X) .* cos (Y / 2)); view (a, -30, 30); drawnow ();
  down (150, 150); up (170, 160);
  assert (near (get (a, 'View'), [-48 48]));
  down (150, 150); up (150, 300); assert (near (get (a, 'View'), [-48 90]));
  down (150, 150, 1, 2); up (150, 150); assert (near (get (a, 'View'), [-30 30]));
  % magnifying a 3-D view changes the picture, not the limits
  z = tempname (); x0 = xl ();
  print (f, z, '-dpng', '-r100'); A = imread ([z '.png']);
  __gui_inject__ (f, 'wheel', 200, 150, 3);
  print (f, z, '-dpng', '-r100'); B = imread ([z '.png']);
  assert (near (xl (), x0) && ! isequal (A, B));
  down (150, 150, 1, 2); up (150, 150);
  print (f, z, '-dpng', '-r100'); B = imread ([z '.png']);
  assert (isequal (A, B)); delete ([z '.png']);
end
close (f);
disp ('PASS: gui_tools');
