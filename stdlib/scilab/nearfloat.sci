function y = nearfloat(d, x)
  // the next ("succ") or previous ("pred") floating point number
  y = zeros(x); s = 1; if d == "pred" then s = -1; end
  for i = 1:size(x, "*")
    a = x(i); m = abs(a);
    if a == 0 then y(i) = s * 4.940656458412465e-324; continue; end
    if m == %inf | isnan(a) then y(i) = a; continue; end
    u = 2 ^ max(floor(log2(m)) - 52, -1074);
    if 2 ^ floor(log2(m)) == m & s * a < 0 then u = u / 2; end
    y(i) = a + s * u;
  end
endfunction
