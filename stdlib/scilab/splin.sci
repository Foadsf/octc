function d = splin(x, y, spline_type, der)
  // derivatives of the cubic spline at the nodes
  if argn(2) < 3 then spline_type = "not_a_knot"; end
  shape = y;
  x = matrix(x, -1, 1); y = matrix(y, -1, 1); n = size(x, 1);
  h = x(2:n) - x(1:n-1); s = (y(2:n) - y(1:n-1)) ./ h;
  if spline_type == "monotone" | spline_type == "fast" | spline_type == "fast_periodic" then
    d = zeros(n, 1);
    if n == 2 then d = [s; s];
    elseif spline_type == "monotone" then
      for i = 2:n-1
        if s(i-1) * s(i) > 0 then
          w1 = 2 * h(i) + h(i-1); w2 = h(i) + 2 * h(i-1);
          d(i) = (w1 + w2) / (w1 / s(i-1) + w2 / s(i));
        end
      end
      d(1) = %sci_pchip_end(h(1), h(2), s(1), s(2));
      d(n) = %sci_pchip_end(h(n-1), h(n-2), s(n-1), s(n-2));
    else
      for i = 2:n-1, d(i) = (h(i) * s(i-1) + h(i-1) * s(i)) / (h(i-1) + h(i)); end
      d(1) = ((2 * h(1) + h(2)) * s(1) - h(1) * s(2)) / (h(1) + h(2));
      d(n) = ((2 * h(n-1) + h(n-2)) * s(n-1) - h(n-1) * s(n-2)) / (h(n-1) + h(n-2));
    end
    d = matrix(d, size(shape)); return;
  end
  if n == 2 & spline_type == "not_a_knot" then d = matrix([s; s], size(shape)); return; end
  A = zeros(n, n); b = zeros(n, 1);
  for i = 2:n-1
    A(i, i-1) = h(i); A(i, i) = 2 * (h(i-1) + h(i)); A(i, i+1) = h(i-1);
    b(i) = 3 * (h(i) * s(i-1) + h(i-1) * s(i));
  end
  select spline_type
  case "clamped" then
    A(1, 1) = 1; b(1) = der(1); A(n, n) = 1; b(n) = der(2);
  case "natural" then
    A(1, 1) = 2; A(1, 2) = 1; b(1) = 3 * s(1); A(n, n) = 2; A(n, n-1) = 1; b(n) = 3 * s(n-1);
  case "periodic" then
    A(1, 1) = 1; A(1, n) = -1;
    A(n, 1) = 2 / h(1); A(n, 2) = 1 / h(1); A(n, n-1) = 1 / h(n-1); A(n, n) = 2 / h(n-1);
    b(n) = 3 * (s(1) / h(1) + s(n-1) / h(n-1));
  else // not a knot
    if n == 3 then
      c = (s(2) - s(1)) / (x(3) - x(1));
      d = [s(1) - c * h(1); s(1) + c * h(1); s(2) + c * h(2)];
      d = matrix(d, size(shape)); return;
    end
    A(1, 1) = h(2); A(1, 2) = h(1) + h(2);
    b(1) = ((h(1) + 2 * (h(1) + h(2))) * h(2) * s(1) + h(1) ^ 2 * s(2)) / (h(1) + h(2));
    A(n, n) = h(n-2); A(n, n-1) = h(n-1) + h(n-2);
    b(n) = ((h(n-1) + 2 * (h(n-1) + h(n-2))) * h(n-2) * s(n-1) + h(n-1) ^ 2 * s(n-2)) / (h(n-1) + h(n-2));
  end
  d = matrix(A \ b, size(shape));
endfunction
