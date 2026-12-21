function m = moment(x, ord, o)
  if argn(2) < 3 then m = sum(x .^ ord) / size(x, "*"); else m = sum(x .^ ord, o) / size(x, o); end
endfunction
