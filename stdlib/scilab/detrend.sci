function y = detrend(x, flag, bp)
  if argn(2) < 2 then flag = "linear"; end
  row = size(x, 1) == 1;
  if row then x = x.'; end
  n = size(x, 1);
  if flag == "constant" | flag == "c" then a = ones(n, 1); else a = [(1:n)' / n, ones(n, 1)]; end
  y = x - a * (a \ x);
  if row then y = y.'; end
endfunction
