function x = lsq(A, b, tol)
  x = pinv(A) * b;
endfunction
