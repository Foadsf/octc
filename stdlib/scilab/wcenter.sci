function y = wcenter(x, orien)
  if argn(2) == 1 then
    y = (x - mean(x)) / stdev(x);
  elseif orien == "r" | orien == 1 then
    y = (x - ones(size(x, 1), 1) * mean(x, "r")) ./ (ones(size(x, 1), 1) * stdev(x, "r"));
  else
    y = (x - mean(x, "c") * ones(1, size(x, 2))) ./ (stdev(x, "c") * ones(1, size(x, 2)));
  end
endfunction
