function r = rcond(A)
  if A == [] then r = %inf; return; end
  if det(A) == 0 then r = 0; return; end
  r = 1 / (norm(A, 1) * norm(inv(A), 1));
endfunction
