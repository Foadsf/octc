function m = mean(x, orien)
  // mean of all elements, of the columns ("r") or of the rows ("c")
  if argn(2) == 1 then
    if x == [] then m = %nan; return; end
    m = sum(x) / size(x, "*");
  else
    if x == [] then m = []; return; end
    m = sum(x, orien) / size(x, orien);
  end
endfunction
