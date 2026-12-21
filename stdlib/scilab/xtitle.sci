function xtitle(t, x, y, z)
  // title and axis labels
  a = gca();
  if argn(2) > 0 then a.title.text = t; end
  if argn(2) > 1 then a.x_label.text = x; end
  if argn(2) > 2 then a.y_label.text = y; end
  if argn(2) > 3 then a.z_label.text = z; end
endfunction
