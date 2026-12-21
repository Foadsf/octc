function varargout = iir(n, ftype, fdesign, frq, delta)
  // bilinear transform of an analog Butterworth or Chebyshev prototype
  w = 2 * tan(%pi * frq);
  [hs, ps, zs, gain] = analpf(n, fdesign, delta, 1);
  select ftype
  case "lp" then pa = w(1) * ps; za = []; k = gain * w(1) ^ n;
  case "hp" then pa = w(1) ./ ps; za = zeros(1, n); k = gain / abs(real(prod(-ps)));
  case "bp" then b = w(2) - w(1); c = w(1) * w(2); q = ps * b / 2; r = sqrt(q .^ 2 - c); pa = [q + r, q - r]; za = zeros(1, n); k = gain * b ^ n;
  case "sb" then b = w(2) - w(1); c = w(1) * w(2); q = b / 2 ./ ps; r = sqrt(q .^ 2 - c); pa = [q + r, q - r]; za = [%i * sqrt(c) * ones(1, n), -%i * sqrt(c) * ones(1, n)]; k = gain / abs(real(prod(-ps)));
  else error("iir: unknown filter type " + ftype);
  end
  p = (2 + pa) ./ (2 - pa); z = -ones(1, size(pa, "*") - size(za, "*")); nz = 1;
  if za <> [] then z = [(2 + za) ./ (2 - za), z]; nz = prod(2 - za); end
  g = real(k * nz / prod(2 - pa));
  if argn(1) > 1 then varargout = list(p, z, g); else varargout = list(syslin("d", g * real(poly(z, "z")), real(poly(p, "z")))); end
endfunction
