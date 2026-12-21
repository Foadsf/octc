function [phi, db] = phasemag(z)
  phi = atan(imag(z), real(z)) * 180 / %pi;
  for k = 2:size(phi, "*") // continuous phase
    while phi(k) - phi(k - 1) > 180, phi(k) = phi(k) - 360; end
    while phi(k) - phi(k - 1) < -180, phi(k) = phi(k) + 360; end
  end
  if phi(1) > 0 & size(phi, "*") > 1 then phi = phi - 360; end
  db = 20 * log10(abs(z));
endfunction
