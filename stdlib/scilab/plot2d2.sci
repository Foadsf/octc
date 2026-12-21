function plot2d2(x, y)
  if argn(2) < 2 then y = x; x = 1:size(y, "*"); end
  %sci_grp(); %gui_stairs(x(:)', y(:)');
endfunction
