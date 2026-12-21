// Controls, callbacks, layouts and handle properties of Scilab programs; runs without a display.
// %gui_inject(figure, event, x, y) is octc's test hook: coordinates from the top left of the window.
f = figure("figure_id", 4, "figure_name", "Controls %d", "axes_size", [400 300], "toolbar", "none", "menubar", "none", "infobar_visible", "off", "tag", "main");
assert_checkequal(typeof(f), "handle"); assert_checkequal(type(f), 9);
assert_checkequal(f.figure_id, 4); assert_checkequal(winsid(), 4); assert_checkequal(f.axes_size, [400 300]);
assert_checkequal(f.background, -2); assert_checkequal(size(f.color_map), [32 3]); assert_checkequal(color("red"), 5);

// a callback is Scilab code: it sees and changes the variables of the script
n = 0; who = ""; log_ = [];
function pressed(k)
  global hits
  hits = hits + k;
endfunction
global hits; hits = 0;
b = uicontrol(f, "style", "pushbutton", "string", "Go", "position", [10 10 80 30], "tag", "go", "callback", "n = n + 1; who = gcbo.tag; pressed(2)");
%gui_inject(f, "click", 30, 275); %gui_inject(f, "click", 30, 275);
assert_checkequal(n, 2); assert_checkequal(who, "go"); assert_checkequal(hits, 4);
b.callback_type = -1; %gui_inject(f, "click", 30, 275); assert_checkequal(n, 2);
b.callback_type = 0; b.enable = "off"; %gui_inject(f, "click", 30, 275); assert_checkequal(n, 2);
b.enable = "on"; set("go", "callback", "n = 10"); %gui_inject(f, "click", 30, 275); assert_checkequal(n, 10);
k = 3; b.callback = "n = " + string(k * 7); %gui_inject(f, "click", 30, 275); assert_checkequal(n, 21);  // text built at run time
b.callback = "pressed"; hits = 0; b.callback = "pressed(5)"; %gui_inject(f, "click", 30, 275); assert_checkequal(hits, 5);
b.callback = "error(""boom""); n = 0"; %gui_inject(f, "click", 30, 275); assert_checkequal(n, 21);  // an error ends the callback only
b.callback = "try, error(""x""); catch, n = 33; end"; %gui_inject(f, "click", 30, 275); assert_checkequal(n, 33);

// check boxes, radio groups, lists, sliders
c = uicontrol(f, "style", "checkbox", "string", "on?", "position", [100 10 80 30], "callback", "log_($+1) = gcbo.value");
%gui_inject(f, "click", 108, 275); %gui_inject(f, "click", 108, 275); assert_checkequal(log_, [1; 0]);
r1 = uicontrol(f, "style", "radiobutton", "groupname", "g", "string", "a", "position", [200 10 60 20], "value", 1, "callback", "x = 1");
r2 = uicontrol(f, "style", "radiobutton", "groupname", "g", "string", "b", "position", [200 40 60 20], "callback", "x = 2");
%gui_inject(f, "click", 208, 250); assert_checkequal([r1.value r2.value x], [0 1 2]);
l = uicontrol(f, "style", "listbox", "string", "one|two|three", "position", [10 60 80 80]);
assert_checkequal(l.string, ["one", "two", "three"]); assert_checkequal(l.value, []);
l.value = 2; assert_checkequal(l.string(l.value), "two"); l.string = l.string([1 3]); assert_checkequal(size(l.string, "*"), 2);
s = uicontrol(f, "style", "slider", "value", 70, "min", 0, "max", 360, "sliderstep", [2 30], "position", [100 60 200 20]);
assert_checkequal(s.value, 70); s.value = 400; assert_checkequal(s.max, 360);
t = uicontrol(f, "style", "table", "string", ["", "A"; "r", "1"], "position", [100 100 120 60]);
assert_checkequal(t.string, ["", "A"; "r", "1"]);
u = uicontrol(f, "string", "x"); assert_checkequal(u.position, [20 40 40 20]); u.position(3) = 99; assert_checkequal(u.position, [20 40 99 20]);
u.user_data = struct("a", 1, "h", b); u.user_data.a = 5; assert_checkequal(u.user_data.a, 5); u.user_data.h.string = "New"; assert_checkequal(b.string, "New");
assert_checktrue(u == u); assert_checktrue(u <> b); assert_checkequal(size([u b; b u]), [2 2]); hh = [u, b]; assert_checkequal(hh(2).tag, "go");
assert_checkequal(findobj("tag", "nothing"), []); assert_checkequal(get("go", "tag"), "go"); assert_checktrue(get("go") == b);
delete(u); assert_checkequal(is_handle_valid(hh), [%f %t]);
assert_checkequal(execstr("b.nosuch = 1", "errcatch"), 999); assert_checktrue(strindex(lasterror(), "nosuch") <> []);
assert_checkequal(execstr("uicontrol(f, ""style"", ""nosuch"")", "errcatch"), 999);

// menus
m = uimenu(f, "label", "File"); q = uimenu(m, "label", "Quit", "callback", "n = 77", "checked", "on");
assert_checkequal([q.label, q.checked, q.type], ["Quit", "on", "uimenu"]); assert_checkequal(f.axes_size, [400 300]);

// layouts: the grid is filled starting with the newest control
g = figure("layout", "grid", "default_axes", "off", "axes_size", [300 200]);
g.layout_options = createLayoutOptions("grid", [2, 2], [10, 20]);
for k = 1:4, p(k) = uicontrol(g, "style", "frame", "constraints", createConstraints("grid"), "tag", "p" + string(k)); end
assert_checkequal(p(4).position, [0 110 145 90]); assert_checkequal(p(1).position, [155 0 145 90]);
clf(g); g.layout = "border"; g.layout_options = createLayoutOptions("border", [5, 7]);
p1 = uicontrol(g, "style", "frame", "constraints", createConstraints("border", "top", [50, 10]));
p2 = uicontrol(g, "style", "frame", "constraints", createConstraints("border", "left", [50, 10]));
p3 = uicontrol(g, "style", "frame", "constraints", createConstraints("border", "center", [50, 10]));
assert_checkequal([p1.position; p2.position; p3.position], [0 190 300 10; 0 0 50 183; 55 0 245 183]);
clf(g); g.layout = "gridbag"; c = createConstraints("gridbag", [1 1 1 1], [1 1], "both", "center", [0 0], [50 50]);
p1 = uicontrol(g, "style", "frame", "constraints", c); c.grid = [2 1 1 1]; c.weight = [3 1]; p2 = uicontrol(g, "style", "frame", "constraints", c);
assert_checkequal([p1.position; p2.position], [0 0 100 200; 100 0 200 200]);
close(g); assert_checkequal(winsid(), 4);

// drawing and graphic entities
scf(f); a = newaxes(); a.margins = [0.5 0.05 0.1 0.6]; x = (0:0.1:6)';
plot2d(x, [sin(x) cos(x)], [2 5]); e = gce();
assert_checkequal(e.type, "Compound"); assert_checkequal(size(e.children, "*"), 2); assert_checkequal(e.children(1).foreground, 5);
e.children(1).thickness = 3; assert_checkequal(e.children.thickness, [3; 1]);
a.data_bounds = [0 -2; 6 2]; assert_checkequal(a.data_bounds, [0 -2; 6 2]); a.title.text = "a_b"; assert_checkequal(a.title.text, "a_b");
xrect(1, 1, 2, 1); e = gce(); assert_checkequal(e.data, [1 1 2 1]); e.background = 3; e.fill_mode = "on"; xstring(4, 1, "note"); e = gce(); assert_checkequal(e.type, "Text");
a.x_label.text = "$\alpha^2$"; xgrid(4); assert_checkequal(a.grid, [4 4]);
png = pathconvert(getenv("OCTC_TEST_OUT", "."), %f) + filesep() + "scilab_controls.png";
xs2png(f, png); assert_checktrue(isfile(png)); mdelete(png);

// a callback may end the program's loop; abort leaves everything
b.callback = "going = %f"; going = %t; k = 0;
while going
  k = k + 1; if k == 5 then %gui_inject(f, "click", 30, 24 + 275); end
end
assert_checkequal(k, 5);
delete(f); assert_checkequal(winsid(), []);
mprintf("PASS: scilab_controls\n");
abort
mprintf("not reached\n");
