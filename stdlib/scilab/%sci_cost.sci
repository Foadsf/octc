function [f, g] = %sci_cost(c, x)
  if type(c) == 15 then
    h = c(1); c(1) = null();
    if h == "NDcost" then
      [f, g, ind] = NDcost(x, 4, c(:));
    else
      [f, g, ind] = h(x, 4, c(:));
    end
  else
    [f, g, ind] = c(x, 4);
  end
  g = g(:);
endfunction
