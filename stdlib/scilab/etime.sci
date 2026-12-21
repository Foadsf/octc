function e = etime(t1, t0)
  function s = secs(t)
    if size(t, "*") == 10 then t = t([1 2 6 7 8 9]) + [0 0 0 0 0 t(10) / 1000]; end
    s = datenum(t(1), t(2), t(3)) * 86400 + t(4) * 3600 + t(5) * 60 + t(6);
  endfunction
  e = secs(t1) - secs(t0);
endfunction
