function y = %sci_bessel(kind, nu, x)
  // real order and argument, from Schlaefli's integrals (series for small arguments)
  if imag(x) <> 0 then error("bessel" + kind + ": octc supports real arguments"); end
  if x < 0 then
    if nu <> int(nu) | kind == "y" | kind == "k" then error("bessel" + kind + ": octc needs x >= 0 for this order"); end
    y = %sci_bessel(kind, nu, -x) * (-1) ^ nu;
    return;
  end
  if nu < 0 & nu == int(nu) then
    y = %sci_bessel(kind, -nu, x);
    if kind == "j" | kind == "y" then y = y * (-1) ^ nu; end
    return;
  end
  if x == 0 then
    select kind
    case "y" then y = -%inf;
    case "k" then y = %inf;
    else y = bool2s(nu == 0);
    end
    return;
  end
  if (kind == "j" | kind == "i") & x * x < 8 * (nu + 1) & nu >= 0 then
    q = x * x / 4; if kind == "j" then q = -q; end
    t = exp(nu * log(x / 2) - gammaln(nu + 1)); y = t; k = 1;
    while abs(t) > 1e-17 * abs(y) & k < 200, t = t * q / (k * (nu + k)); y = y + t; k = k + 1; end
    return;
  end
  n = ceil((x + abs(nu)) / 6) + 6; frac = nu <> int(nu);
  select kind
  case "j" then
    deff("r=f(t)", "r=cos(nu*t-x*sin(t))"); y = %sci_gl(f, 0, %pi, n) / %pi;
    if frac then
      deff("r=g(t)", "r=exp(-x*sinh(t)-nu*t)"); y = y - sin(nu * %pi) / %pi * %sci_gl(g, 0, asinh(750 / x), 60);
    end
  case "y" then
    deff("r=f(t)", "r=sin(x*sin(t)-nu*t)"); y = %sci_gl(f, 0, %pi, n) / %pi;
    c = cos(nu * %pi);
    deff("r=g(t)", "r=exp(nu*t-x*sinh(t))+c*exp(-nu*t-x*sinh(t))"); y = y - %sci_gl(g, 0, asinh(750 / x) + 2, 100) / %pi;
  case "i" then
    deff("r=f(t)", "r=exp(x*(cos(t)-1)).*cos(nu*t)"); y = %sci_gl(f, 0, %pi, n) / %pi;
    if frac then
      deff("r=g(t)", "r=exp(-x*(cosh(t)+1)-nu*t)"); y = y - sin(nu * %pi) / %pi * %sci_gl(g, 0, acosh(1 + 750 / x), 60);
    end
    y = y * exp(x);
  case "k" then
    deff("r=f(t)", "r=exp(-x*(cosh(t)-1)).*cosh(nu*t)"); y = %sci_gl(f, 0, acosh(1 + 750 / x), 60) * exp(-x);
  end
endfunction
