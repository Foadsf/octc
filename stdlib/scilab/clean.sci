function y = clean(x, epsa, epsr)
  // small coefficients become zero
  if argn(2) < 3 then epsr = 1e-10; end
  if argn(2) < 2 then epsa = 1e-10; end
  if type(x) == 2 then
    y = x;
    for i = 1:size(x, "*"), y(i) = poly(clean(coeff(x(i)), epsa, epsr), varn(x), "coeff"); end
    return;
  end
  lim = max(epsa, epsr * norm(x, 1));
  y = x; r = real(x); r(abs(r) < lim) = 0;
  if isreal(x) then y = r; else s = imag(x); s(abs(s) < lim) = 0; y = r + %i * s; end
endfunction
