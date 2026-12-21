function [u, H] = householder(v, w)
  // the unit vector u whose reflection eye() - 2*u*u' maps v onto the direction of w
  if argn(2) < 2 then w = eye(v); end
  u = v - norm(v) / norm(w) * w; n = norm(u); if n > 0 then u = u / n; end
  if argn(1) > 1 then H = eye(size(v, "*"), size(v, "*")) - 2 * u * u'; end
endfunction
