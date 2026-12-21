function xstring(x, y, s, ang, bx)
  // text whose lower-left corner is (x, y); rows of s are lines
  %sci_grp(%f);
  n = max(size(x, "*"), size(y, "*"));
  %gui_text(x(1), y(1), " ", "verticalalignment", "bottom");
  e = %sci_ent(); e.text = s; e.font_size = 1;
  if isdef("ang", "local") then e.font_angle = ang; end
  if isdef("bx", "local") then if bx <> 0 then e.box = "on"; end; end
endfunction
