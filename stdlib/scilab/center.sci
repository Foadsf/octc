function y = center(x, orien)
  // subtract the mean and divide by nothing: centered data
  if argn(2) == 1 then
    y = x - mean(x);
  elseif orien == "r" | orien == 1 then
    y = x - ones(size(x, 1), 1) * mean(x, "r");
  else
    y = x - mean(x, "c") * ones(1, size(x, 2));
  end
endfunction
