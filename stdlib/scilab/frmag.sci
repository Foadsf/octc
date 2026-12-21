function [xm, fr] = frmag(sys, den, npts)
  // magnitude of a digital filter at npts frequencies in [0, 0.5]
  if argn(2) == 2 then npts = den; if typeof(sys) == "rational" then den = sys.den; num = sys.num; else num = sys; den = 1; end, else num = sys; end
  fr = (0:npts - 1) / (2 * npts); z = exp(2 * %pi * %i * fr);
  if type(num) == 1 & size(num, "*") > 1 then num = poly(matrix(num, 1, -1), "z", "c"); end
  if type(den) == 1 & size(den, "*") > 1 then den = poly(matrix(den, 1, -1), "z", "c"); end
  if type(num) == 2 then num = horner(num, z); end
  if type(den) == 2 then den = horner(den, z); end
  xm = abs(num ./ den);
endfunction
