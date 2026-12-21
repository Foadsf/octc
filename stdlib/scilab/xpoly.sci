function xpoly(x, y, dtype, closed)
  // polyline (or "marks") in the current axes; the axes are left as they are
  %sci_grp(%f);
  if ~isdef("dtype", "local") then dtype = "lines"; end
  if isdef("closed", "local") then if closed then x = [x(:); x(1)]; y = [y(:); y(1)]; end; end
  if dtype == "marks" then %gui_plot(x(:), y(:), "k."); else %gui_plot(x(:), y(:), "k-"); end
  %sci_ent();
endfunction
