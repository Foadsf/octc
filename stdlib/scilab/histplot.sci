function histplot(n, data, normalization)
  // histogram; normalized by default
  if argn(2) < 3 then normalization = %t; end
  data = data(:)';
  if size(n, "*") == 1 then x = linspace(min(data), max(data), n + 1); else x = n(:)'; end
  c = histc(data, x);
  if normalization then c = c ./ (size(data, "*") * (x(2:$) - x(1:$-1))); end
  px = matrix([x; x], 1, -1); py = [0, matrix([c; c], 1, -1), 0];
  %sci_grp(); %gui_plot(px, py, "k-");
  for k = 1:size(c, "*"), %gui_plot([x(k), x(k)], [0, c(k)], "k-"); end
endfunction
