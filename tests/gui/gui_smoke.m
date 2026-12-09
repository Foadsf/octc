% GUI runtime smoke test for octc: handle graphics objects, properties, callbacks,
% plotting and PNG export. Prints "PASS: gui_smoke" on success. Works headless
% (OCTC_GUI=headless) and against a real window system.
1;

function on_push (src, evt, tag)
  d = guidata (src);
  d.clicks += 1;
  d.last = tag;
  guidata (src, d);
end

function on_slider (src, ~)
  setappdata (ancestor (src, "figure"), "slider_value", get (src, "Value"));
end

function on_bad (~, ~)
  error ("deliberate callback failure");
end

function on_key (src, evt)
  setappdata (src, "last_key", evt.Key);
end

fig = figure ("Visible", "off", "Name", "octc gui smoke", "NumberTitle", "off", ...
              "Position", [100 100 640 420], "KeyPressFcn", @on_key);
assert (isfigure (fig));
assert (strcmp (get (fig, "Name"), "octc gui smoke"));
cleanup = onCleanup (@() close (fig));

guidata (fig, struct ("clicks", 0, "last", ""));
b1 = uicontrol (fig, "Style", "pushbutton", "String", "One", "Position", [10 10 80 26], ...
                "Callback", {@on_push, "one"});
b2 = uicontrol (fig, "Style", "pushbutton", "String", "Two", "Position", [100 10 80 26], ...
                "Callback", {@on_push, "two"});
sl = uicontrol (fig, "Style", "slider", "Min", 0, "Max", 10, "Value", 2, ...
                "Position", [190 14 140 20], "Callback", @on_slider);
ed = uicontrol (fig, "Style", "edit", "String", "3.5", "Position", [340 10 60 26]);
pm = uicontrol (fig, "Style", "popupmenu", "String", {"red", "green", "blue"}, ...
                "Value", 2, "Position", [410 10 90 26]);
bad = uicontrol (fig, "Style", "pushbutton", "String", "Bad", "Callback", @on_bad);

% property system: abbreviations, case-insensitivity, defaults, handles
assert (strcmpi (get (b1, "style"), "pushbutton"));
assert (get (sl, "Max"), 10);
assert (str2double (get (ed, "String")), 3.5);
items = get (pm, "String");
assert (items{get (pm, "Value")}, "green");
assert (get (b1, "Parent"), fig);
assert (numel (findobj (fig, "Style", "pushbutton")), 3);
assert (isempty (findobj (fig, "Tag", "nothing")));
set (b2, "Tag", "second");
assert (findobj (fig, "Tag", "second"), b2);

% callbacks: {fh, args}, plain handle, and an erroring callback that must not abort
cb = get (b1, "Callback");
feval (cb{1}, b1, [], cb{2:end});
cb = get (b2, "Callback");
feval (cb{1}, b2, [], cb{2:end});
d = guidata (fig);
assert (d.clicks, 2);
assert (d.last, "two");
set (sl, "Value", 7.5);
feval (get (sl, "Callback"), sl, []);
assert (getappdata (fig, "slider_value"), 7.5);
kf = get (fig, "KeyPressFcn");
kf (fig, struct ("Key", "space", "Character", " ", "Modifier", {{}}));
assert (getappdata (fig, "last_key"), "space");
try
  feval (get (bad, "Callback"), bad, []);
  assert (false, "callback error was swallowed");
catch err
  assert (! isempty (strfind (err.message, "deliberate")));
end

% plotting into axes placed above the controls
ax = axes ("Parent", fig, "Units", "pixels", "Position", [50 70 560 320]);
x = linspace (0, 2*pi, 100);
h1 = plot (ax, x, sin (x), "LineWidth", 2);
hold (ax, "on");
h2 = plot (ax, x, cos (x), "--r");
hold (ax, "off");
xlabel (ax, "t");
ylabel (ax, "y");
title (ax, "sin and cos");
legend (ax, "sin", "cos");
grid (ax, "on");
assert (numel (findobj (ax, "Type", "line")), 2);
assert (get (h1, "LineWidth"), 2);
xd = get (h2, "XData");
assert (numel (xd), 100);
xl = xlim (ax);
assert (xl(1) <= 0 && xl(2) >= 2*pi);
drawnow ();

% PNG export of the whole figure, controls included
png = [tempname() ".png"];
print (fig, png, "-dpng", "-r96");
fid = fopen (png, "rb");
sig = fread (fid, 8, "uint8")';
fclose (fid);
assert (sig, [137 80 78 71 13 10 26 10]);
info = dir (png);
assert (info.bytes > 2000);
delete (png);

% deletion semantics
delete (bad);
assert (! ishandle (bad));
clear cleanup
assert (! ishandle (fig));
assert (isempty (findall (0, "Type", "figure")));
disp ("PASS: gui_smoke");
