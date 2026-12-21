function [f, r] = %sci_frange(sys, args)
  // the frequency arguments of bode & co: (sys [, fmin, fmax] | [, frq])
  args = args; f = [];
  num = list(); for k = 1:size(args), if type(args(k)) == 1 then num($ + 1) = args(k); end, end
  if size(num) >= 2 then f = logspace(log10(num(1)), log10(num(2)), 400);
  elseif size(num) == 1 then f = num(1);
  else
    if typeof(sys) == "state-space" then h = ss2tf(sys); else h = sys; end
    w = abs([roots(h.num); roots(h.den)]); w = w(w > 1e-8);
    if w == [] then w = 1; end
    lo = floor(log10(min(w) / (2 * %pi))) - 1; hi = ceil(log10(max(w) / (2 * %pi))) + 1;
    if h.dt <> "c" & h.dt <> [] then t = 1; if type(h.dt) == 1 then t = h.dt; end, hi = min(hi, log10(0.5 / t)); lo = min(lo, hi - 2); end
    f = logspace(lo, hi, 400);
  end
  [f, r] = repfreq(sys, f);
endfunction
