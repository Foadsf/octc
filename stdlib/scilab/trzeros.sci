function z = trzeros(sl)
  if typeof(sl) == "state-space" then sl = ss2tf(sl); end
  z = roots(sl.num);
endfunction
