function S = ss2ss(S, T, F, G)
  [A, B, C, D, X0] = abcd(S);
  if argn(2) > 2 then A = A + B * F; C = C + D * F; end
  if argn(2) > 3 then A = A + G * C; B = B + G * D; end
  Ti = inv(T);
  S = syslin(S.dt, Ti * A * T, Ti * B, C * T, D, Ti * X0);
endfunction
