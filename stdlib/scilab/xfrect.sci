function xfrect(x, y, w, h)
  if argn(2) == 1 then y = x(2); w = x(3); h = x(4); x = x(1); end
  xrect(x, y, w, h);
  e = gce(); e.fill_mode = "on";
endfunction
