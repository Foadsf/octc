function contour(x, y, z, n)
  if type(z) == 13 then z = feval(x, y, z); end
  %sci_grp();
  %gui_contour(x, y, z', n);
endfunction
