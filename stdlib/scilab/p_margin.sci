function [pm, fr] = p_margin(h)
  if typeof(h) == "state-space" then h = ss2tf(h); end
  if h.dt <> "c" & h.dt <> [] then error("p_margin: octc supports continuous-time systems"); end
  pm = []; fr = []; best = %inf; w = poly(0, "w");
  n = horner(h.num, %i * w); d = horner(h.den, %i * w);
  r = roots(real(n * conj(n) - d * conj(d)));
  for k = 1:size(r, "*")
    if abs(imag(r(k))) < 1e-6 * (1 + abs(r(k))) & real(r(k)) > 0 then
      v = horner(h, %i * real(r(k)));
      m = pmodulo(atan(imag(v), real(v)) * 180 / %pi, 360) - 180;
      if abs(m) < best then best = abs(m); pm = m; fr = real(r(k)) / (2 * %pi); end
    end
  end
endfunction
