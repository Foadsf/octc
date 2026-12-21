function M = csvTextScan(txt, separator, decimal, conversion)
  if argn(2) < 2 then separator = ","; end
  if argn(2) < 4 then conversion = "double"; end
  M = [];
  for i = 1:size(txt, "*")
    r = strsplit(txt(i), separator)';
    if conversion == "double" then r = strtod(r); end
    M = [M; r];
  end
endfunction
