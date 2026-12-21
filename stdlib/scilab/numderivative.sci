function J = numderivative(f, x, h, order)
  // Jacobian matrix by finite differences (order 1, 2 or 4)
  if argn(2) < 4 then order = 2; end
  if argn(2) < 3 then h = []; end
  n = size(x, "*");
  J = [];
  if h == [] then
    select order, case 1 then e = %eps ^ (1/2), case 2 then e = %eps ^ (1/3), else e = %eps ^ (1/5), end
    h = zeros(n, 1);
    for i = 1:n, h(i) = e * max(abs(x(i)), 1); end
  elseif size(h, "*") == 1 then
    h = h * ones(n, 1);
  end
  for i = 1:n
    a = x; b = x; c = x; d = x;
    a(i) = x(i) + h(i); b(i) = x(i) - h(i);
    select order
    case 1 then
      g = (%sci_feval1(f, a) - %sci_feval1(f, x)) / (a(i) - x(i));
    case 2 then
      g = (%sci_feval1(f, a) - %sci_feval1(f, b)) / (a(i) - b(i));
    else
      c(i) = x(i) + 2 * h(i); d(i) = x(i) - 2 * h(i);
      g = (8 * (%sci_feval1(f, a) - %sci_feval1(f, b)) - (%sci_feval1(f, c) - %sci_feval1(f, d))) / (12 * h(i));
    end
    J = [J, g(:)];
  end
endfunction
