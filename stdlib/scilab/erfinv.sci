function y = erfinv(x)
  y = zeros(x);
  for i = 1:size(x, "*")
    p = x(i);
    if abs(p) >= 1 then if abs(p) == 1 then y(i) = p * %inf; else y(i) = %nan; end; continue; end
    w = log((1 - p) * (1 + p)); a = 0.147; u = 2 / (%pi * a) + w / 2;
    t = sign(p) * sqrt(sqrt(u ^ 2 - w / a) - u);
    for k = 1:4
      e = erf(t) - p; if abs(p) > 0.5 then e = (1 - abs(p) - erfc(abs(t))) * sign(p); end
      g = 2 / sqrt(%pi) * exp(-t ^ 2); d = e / g; t = t - d / (1 + t * d);
    end
    y(i) = t;
  end
endfunction
