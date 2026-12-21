function csvWrite(M, filename, separator, decimal, precision)
  if argn(2) < 3 then separator = ","; end
  if separator == [] then separator = ","; end
  if argn(2) < 5 then precision = "%.17g"; end
  if type(precision) == 1 then precision = "%." + string(precision) + "g"; end
  t = emptystr(size(M, 1), 1);
  for i = 1:size(M, 1)
    r = "";
    for j = 1:size(M, 2)
      if j > 1 then r = r + separator; end
      if type(M) == 10 then r = r + M(i, j); else r = r + msprintf(precision, M(i, j)); end
    end
    t(i) = r;
  end
  mputl(t, filename);
endfunction
