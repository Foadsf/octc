function m = cmoment(x, ord, o)
  if argn(2) < 3 then
    m = sum((x - mean(x)) .^ ord) / size(x, "*");
  else
    y = center(x, o);
    m = sum(y .^ ord, o) / size(x, o);
  end
endfunction
