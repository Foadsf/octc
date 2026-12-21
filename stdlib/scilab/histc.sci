function [cf, ind] = histc(data, bins, normalization)
  // numbers of data in the classes given by their edges, or in n equal classes
  if argn(2) < 3 then normalization = %f; end
  if size(bins, "*") == 1 then bins = linspace(min(data), max(data), bins + 1); end
  [ind, cf, info] = dsearch(data, bins);
  if normalization then cf = cf ./ (size(data, "*") * (bins(2:$) - bins(1:$-1))); end
endfunction
