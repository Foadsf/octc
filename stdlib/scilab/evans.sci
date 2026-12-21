function evans(h, kmax)
  // root locus of 1 + k * h
  if typeof(h) == "state-space" then h = ss2tf(h); end
  if argn(2) < 2 then kmax = 0; end
  if kmax <= 0 then
    kmax = 1; n0 = coeff(h.num); if n0(1) <> 0 then kmax = 50 * max(abs(coeff(h.den))) / max(abs(n0)); end
  end
  k = [0 logspace(log10(kmax) - 6, log10(kmax), 400)]; p = roots(h.den); R = zeros(size(p, "*"), size(k, "*"));
  for i = 1:size(k, "*")
    q = roots(h.den + k(i) * h.num);
    if i > 1 then  // keep every branch in one row
      for j = 1:size(p, "*"), [m, l] = min(abs(q - R(j, i - 1))); R(j, i) = q(l); q(l) = []; end
    else R(:, 1) = p; end
  end
  %sci_grp();
  for j = 1:size(p, "*"), %gui_plot(real(R(j, :)), imag(R(j, :))); end
  %gui_plot(real(p), imag(p), "kx"); z = roots(h.num); if z <> [] then %gui_plot(real(z), imag(z), "ko"); end
  xgrid(-1); title("Evans root locus"); xlabel("Real axis"); ylabel("Imaginary axis");
endfunction
