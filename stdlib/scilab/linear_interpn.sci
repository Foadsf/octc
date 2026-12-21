function v = linear_interpn(varargin)
  // (xp1, .., xpn, x1, .., xn, table [, out_mode]) for n = 1, 2
  k = size(varargin); mode_ = "C0"; if type(varargin(k)) == 10 then mode_ = varargin(k); k = k - 1; end
  n = (k - 1) / 2; T = varargin(k); if n > 2 then error("linear_interpn: octc supports one and two dimensions"); end
  xp = varargin(1); v = zeros(xp); ix = list(); tt = list(); out = xp <> xp;
  for d = 1:n
    p = varargin(d); g = varargin(n + d); m = size(g, "*"); a = zeros(p); w = zeros(p);
    for q = 1:size(p, "*")
      z = p(q);
      if z < g(1) | z > g(m) then
        out(q) = %t;
        select mode_
        case "C0" then z = max(g(1), min(g(m), z));
        case "periodic" then z = g(1) + pmodulo(z - g(1), g(m) - g(1));
        end
      end
      j = max(1, min(m - 1, sum(g(:) <= z))); a(q) = j; w(q) = (z - g(j)) / (g(j + 1) - g(j));
    end
    ix(d) = a; tt(d) = w;
  end
  for q = 1:size(xp, "*")
    if out(q) & mode_ == "by_zero" then v(q) = 0;
    elseif out(q) & mode_ == "by_nan" then v(q) = %nan;
    elseif n == 1 then j = ix(1)(q); w = tt(1)(q); v(q) = T(j) * (1 - w) + T(j + 1) * w;
    else i = ix(1)(q); j = ix(2)(q); a = tt(1)(q); b = tt(2)(q);
      v(q) = (T(i, j) * (1 - b) + T(i, j + 1) * b) * (1 - a) + (T(i + 1, j) * (1 - b) + T(i + 1, j + 1) * b) * a;
    end
  end
endfunction
