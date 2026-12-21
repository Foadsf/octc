function xrects(r, fill)
  // one rectangle per column of r; fill > 0: colour of the interior, < 0: of the outline
  if argn(2) < 2 then fill = -ones(1, size(r, 2)); end
  for k = 1:size(r, 2)
    xrect(r(1, k), r(2, k), r(3, k), r(4, k)); e = gce();
    if fill(k) > 0 then e.background = fill(k); e.fill_mode = "on"; elseif fill(k) < 0 then e.foreground = -fill(k); end
  end
endfunction
