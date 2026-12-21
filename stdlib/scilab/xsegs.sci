function xsegs(x, y, style)
  // segments given by the columns of x and y
  if size(x, 1) <> 2 then x = matrix(x, 2, -1); y = matrix(y, 2, -1); end
  %sci_grp(%f);
  for k = 1:size(x, 2)
    %gui_plot(x(:, k), y(:, k), "k-");
    if isdef("style", "local") then e = gce(); c = e.children(1); c.foreground = style(min(k, size(style, "*"))); end
  end
  if size(x, 2) == 1 then %sci_ent(); end
endfunction
