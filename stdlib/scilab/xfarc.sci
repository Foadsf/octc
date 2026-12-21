function xfarc(x, y, w, h, a1, a2)
  // elliptic arc in the box with upper-left corner (x, y); angles in 1/64 degree
  if argn(2) == 1 then y = x(2); w = x(3); h = x(4); a1 = x(5); a2 = x(6); x = x(1); end
  %sci_grp(%f);
  t = linspace(a1, a1 + a2, 121)' / 64 * %pi / 180;
  px = x + w / 2 + w / 2 * cos(t); py = y - h / 2 + h / 2 * sin(t);
  if abs(a2) < 360 * 64 then px = [px; x + w / 2]; py = [py; y - h / 2]; end
  %gui_fill(px, py, "k");
  %sci_ent();
endfunction
