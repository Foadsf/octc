function y = erfcx(x)
  y = zeros(x);
  for k = 1:size(x, "*")
    t = x(k);
    if t < 10 then
      y(k) = exp(t * t) * erfc(t);
    else
      c = 0;  // continued fraction
      for n = 40:-1:1, c = (n / 2) / (t + c); end
      y(k) = 1 / sqrt(%pi) / (t + c);
    end
  end
endfunction
