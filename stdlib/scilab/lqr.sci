function [K, X] = lqr(P, Q, R, S)
  // state feedback u = K*x; P is syslin(dom, A, B2, C1, D12), or the plant with weights Q, R [, S]
  [A, B, C, D] = abcd(P);
  if argn(2) < 2 then
    Q = C' * C; R = D' * D; S = D' * C;
  elseif argn(2) < 4 then
    S = zeros(size(B, 2), size(A, 1));
  end
  if size(S, 1) <> size(B, 2) then S = S'; end
  A1 = A - B / R * S; Q1 = Q - S' / R * S;
  if P.dt == "c" | P.dt == [] then
    X = riccati(A1, B / R * B', Q1, "c"); K = -R \ (B' * X + S);
  else
    X = riccati(A1, B / R * B', Q1, "d"); K = -(R + B' * X * B) \ (B' * X * A + S);
  end
endfunction
