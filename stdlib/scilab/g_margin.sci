function [gm, fr] = g_margin(h)
  if typeof(h) == "state-space" then h = ss2tf(h); end
  gm = %inf; fr = [];
  r = roots(imag(horner(h.num, %i * poly(0, "w")) * conj(horner(h.den, %i * poly(0, "w")))));
  if h.dt <> "c" & h.dt <> [] then error("g_margin: octc supports continuous-time systems"); end
  for k = 1:size(r, "*")
    if abs(imag(r(k))) < 1e-6 * (1 + abs(r(k))) & real(r(k)) > 1e-10 then
      v = horner(h, %i * real(r(k)));
      if real(v) < 0 & -20 * log10(abs(v)) < gm then gm = -20 * log10(abs(v)); fr = real(r(k)) / (2 * %pi); end
    end
  end
endfunction
