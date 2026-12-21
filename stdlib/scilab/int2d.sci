function [I, err] = int2d(X, Y, f, params)
  // sum of the integrals of f(x, y) over the triangles X(:, k), Y(:, k); adaptive subdivision
  if size(X, 1) == 1 then X = X'; Y = Y'; end
  I = 0; err = 0; stack = list(); tol = 1e-10; if argn(2) > 3 then tol = params(1); end
  if argn(2) > 3 then if params(1) <= 0 then tol = 1e-10; end, end
  function s = rule(x, y)
    // 7-point formula squared up to degree 5
    a1 = 0.0597158717897698; b1 = 0.4701420641051151; a2 = 0.7974269853530873; b2 = 0.1012865073234563;
    L = [1/3 1/3 1/3; a1 b1 b1; b1 a1 b1; b1 b1 a1; a2 b2 b2; b2 a2 b2; b2 b2 a2];
    w = [0.225 0.1323941527885062 0.1323941527885062 0.1323941527885062 0.1259391805448271 0.1259391805448271 0.1259391805448271];
    s = 0;
    for q = 1:7, s = s + w(q) * f(L(q, :) * x, L(q, :) * y); end
    s = s * abs((x(2) - x(1)) * (y(3) - y(1)) - (x(3) - x(1)) * (y(2) - y(1))) / 2;
  endfunction
  for k = 1:size(X, 2)
    stack = list(list(X(:, k), Y(:, k), rule(X(:, k), Y(:, k)), tol / size(X, 2), 0));
    while size(stack) > 0
      t = stack($); stack($) = null(); x = t(1); y = t(2);
      mx = [(x(1) + x(2)) / 2; (x(2) + x(3)) / 2; (x(3) + x(1)) / 2]; my = [(y(1) + y(2)) / 2; (y(2) + y(3)) / 2; (y(3) + y(1)) / 2];
      xs = [x(1) x(2) x(3) mx(1); mx(1) mx(2) mx(3) mx(2); mx(3) mx(1) mx(2) mx(3)]; ys = [y(1) y(2) y(3) my(1); my(1) my(2) my(3) my(2); my(3) my(1) my(2) my(3)];
      v = zeros(1, 4); for j = 1:4, v(j) = rule(xs(:, j), ys(:, j)); end
      e = abs(sum(v) - t(3)) / 63;
      if e <= t(4) | e <= 1e-15 * abs(sum(v)) | t(5) >= 12 then I = I + sum(v) + (sum(v) - t(3)) / 63; err = err + e;
      else for j = 1:4, stack($ + 1) = list(xs(:, j), ys(:, j), v(j), t(4) / 4, t(5) + 1); end, end
    end
  end
endfunction
