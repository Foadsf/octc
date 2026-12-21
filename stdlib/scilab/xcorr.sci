function [c, ind] = xcorr(x, varargin)
  y = []; mlag = []; sc = "none";
  for k = 1:size(varargin)
    v = varargin(k);
    if type(v) == 10 then sc = v; elseif size(v, "*") == 1 & (k > 1 | size(x, "*") > 1) then mlag = v; else y = v; end
  end
  auto = y == []; if auto then y = x; end
  row = size(x, 1) == 1; x = x(:); y = y(:); nx = size(x, "*"); ny = size(y, "*"); n = max(nx, ny);
  x(n + 1) = 0; x = x(1:n); y(n + 1) = 0; y = y(1:n);
  if mlag == [] then mlag = n - 1; end
  ind = -mlag:mlag; c = zeros(2 * mlag + 1, 1);
  for i = 1:size(ind, "*")
    k = ind(i);
    if abs(k) < n then
      if k >= 0 then c(i) = sum(x(1+k:n) .* conj(y(1:n-k))); else c(i) = sum(x(1:n+k) .* conj(y(1-k:n))); end
    end
  end
  select sc
  case "biased" then c = c / n;
  case "unbiased" then c = c ./ (n - abs(ind'));
  case "coeff" then c = c / sqrt(sum(abs(x) .^ 2) * sum(abs(y) .^ 2));
  end
  if row then c = matrix(c, 1, -1); end
endfunction
