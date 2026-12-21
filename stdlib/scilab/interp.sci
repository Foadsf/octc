function [yq, dq] = interp(xq, x, y, d, out_mode)
  // piecewise cubic Hermite evaluation; outside: "by_zero", "C0", "natural", "linear", "periodic", "by_nan"
  if argn(2) < 5 then out_mode = "C0"; end
  yq = zeros(xq); dq = zeros(xq); n = size(x, "*");
  for i = 1:size(xq, "*")
    t = xq(i);
    if out_mode == "periodic" then t = x(1) + pmodulo(t - x(1), x(n) - x(1)); end
    if t < x(1) | t > x(n) then
      if t < x(1) then e = 1; else e = n; end
      if out_mode == "C0" then yq(i) = y(e); continue;
      elseif out_mode == "by_zero" then continue;
      elseif out_mode == "by_nan" then yq(i) = %nan; dq(i) = %nan; continue;
      elseif out_mode == "linear" then yq(i) = y(e) + d(e) * (t - x(e)); dq(i) = d(e); continue; end
    end
    k = min(max(size(find(x <= t), "*"), 1), n - 1);
    h = x(k + 1) - x(k); u = (t - x(k)) / h; s = (y(k + 1) - y(k)) / h;
    c2 = (3 * s - 2 * d(k) - d(k + 1)) / h; c3 = (d(k) + d(k + 1) - 2 * s) / h ^ 2;
    w = t - x(k);
    yq(i) = y(k) + w * (d(k) + w * (c2 + w * c3));
    dq(i) = d(k) + w * (2 * c2 + 3 * w * c3);
  end
endfunction
