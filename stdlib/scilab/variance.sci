function [v, m] = variance(x, orien, w)
  // variance; w = 1 or "*" normalizes by n instead of n - 1
  if argn(2) < 2 then orien = "*"; end
  if argn(2) < 3 then w = 0; end
  if x == [] then v = %nan; m = %nan; return; end
  if orien == "*" then
    n = size(x, "*"); m = mean(x); d = abs(x(:) - m) .^ 2;
    if n == 1 then v = 0; return; end
    v = sum(d);
  else
    n = size(x, orien); m = mean(x, orien);
    if orien == "r" | orien == 1 then d = x - ones(n, 1) * m; else d = x - m * ones(1, n); end
    v = sum(abs(d) .^ 2, orien);
    if n == 1 then v = 0 * v; return; end
  end
  if w == 0 then v = v / (n - 1); else v = v / n; end
endfunction
