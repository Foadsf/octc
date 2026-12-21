function [K, X] = lqe(P, Qww, Rvv, Swv)
  // observer gain: A + K*C is stable
  [A, B, C, D] = abcd(P);
  if argn(2) < 2 then
    Q = syslin(P.dt, A', C', B', D'); [K, X] = lqr(Q);
  elseif argn(2) < 4 then
    [K, X] = lqr(syslin(P.dt, A', C', eye(A)), Qww, Rvv);
  else
    [K, X] = lqr(syslin(P.dt, A', C', eye(A)), Qww, Rvv, Swv);
  end
  K = K';
endfunction
