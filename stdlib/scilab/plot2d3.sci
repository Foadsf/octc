function plot2d3(x, y)
  if argn(2) < 2 then y = x; x = 1:size(y, "*"); end
  %sci_grp();
  for k = 1:size(x, "*"), %gui_plot([x(k), x(k)], [0, y(k)], "k-"); end
endfunction
