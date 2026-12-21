function [ro, theta] = polar(a)
  // a = ro * expm(%i * theta)
  if size(a, "*") == 1 then
    ro = abs(a); theta = atan(imag(a), real(a)) + 0 * %i;
  else
    [U, s, V] = svd(a); ro = U * s * U'; ro = (ro + ro') / 2; theta = -%i * logm(U * V');
  end
endfunction
