function [frq, rep] = repfreq(sys, a, b)
  // frequency response; the frequencies are in hertz
  if argn(2) == 2 then frq = a; else frq = logspace(log10(a), log10(b), 100); end
  if typeof(sys) == "state-space" then sys = ss2tf(sys); end
  dt = sys.dt;
  if dt == "c" | dt == [] then w = 2 * %pi * %i * frq; elseif dt == "d" then w = exp(2 * %pi * %i * frq); else w = exp(2 * %pi * %i * dt * frq); end
  rep = horner(sys.num, w) ./ horner(sys.den, w);
  if argn(1) < 2 then frq = rep; end
endfunction
