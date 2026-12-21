function [a, b, c, d, x0] = abcd(sl)
  if typeof(sl) <> "state-space" then sl = tf2ss(sl); end
  a = sl.A; b = sl.B; c = sl.C; d = sl.D; x0 = sl.X0;
endfunction
