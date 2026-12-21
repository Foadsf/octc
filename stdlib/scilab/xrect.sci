function xrect(x, y, w, h)
  // rectangle given by its upper-left corner, width and height
  if argn(2) == 1 then y = x(2); w = x(3); h = x(4); x = x(1); end
  %sci_grp(%f);
  %gui_fill([x; x + w; x + w; x], [y; y; y - h; y - h], "k");
  e = %sci_ent("rect"); e.data = [x, y, w, h]; e.fill_mode = "off";
endfunction
