function w = window(wtype, n, par)
  t = 2 * %pi * (0:n-1) / (n - 1);
  select wtype
  case "re" then w = ones(1, n);
  case "tr" then
    k = 1:n; if modulo(n, 2) == 1 then w = 1 - abs(2 * k - n - 1) / (n + 1); else w = 1 - abs(2 * k - n - 1) / n; end
  case "hm" then w = 0.54 - 0.46 * cos(t);
  case "hn" then w = 0.5 - 0.5 * cos(t);
  case "kr" then  // Kaiser: ratio of modified Bessel functions I0
    u = par(1) * sqrt(1 - ((0:n-1) * 2 / (n - 1) - 1) .^ 2); w = zeros(u);
    function s = i0(z)
      s = 1; a = 1; for k = 1:200, a = a * (z / 2 / k) ^ 2; s = s + a; end
    endfunction
    for k = 1:n, w(k) = i0(u(k)); end
    w = w / i0(par(1));
  else error("window: only the re, tr, hm, hn and kr windows are supported by octc");
  end
endfunction
