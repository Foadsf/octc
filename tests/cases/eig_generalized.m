% Generalized eigenvalue problem eig(A, B): symmetric SPD and general nonsingular B.
A = [6, -2, 0; -2, 4, -1; 0, -1, 3];
B = [2, 0, 0; 0, 3, 0; 0, 0, 5];

d1 = sort(eig(A, B));
fprintf('spd_eigs: %.6f %.6f %.6f\n', d1(1), d1(2), d1(3));

[V, D] = eig(A, B);
res_spd = norm(A * V - B * V * D, 'fro');
orth_spd = norm(V' * B * V - eye(3), 'fro');
fprintf('spd_ok: %d %d\n', res_spd < 1e-11, orth_spd < 1e-11);

% Non-diagonal SPD B
B2 = [4, 1, 0; 1, 3, 1; 0, 1, 2];
[V2, D2] = eig(A, B2);
d2 = sort(real(diag(D2)));
fprintf('spd2_eigs: %.6f %.6f %.6f\n', d2(1), d2(2), d2(3));
fprintf('spd2_ok: %d %d\n', norm(A * V2 - B2 * V2 * D2, 'fro') < 1e-11, norm(V2' * B2 * V2 - eye(3), 'fro') < 1e-11);

% Non-symmetric A with nonsingular B
An = [1, 2, 0; 0, 3, 4; 2, 0, 5];
Bn = [2, 1, 0; 0, 2, 1; 1, 0, 3];
[Vn, Dn] = eig(An, Bn);
dn = sort(real(diag(Dn)));
fprintf('gen_ok: %d\n', norm(An * Vn - Bn * Vn * Dn, 'fro') < 1e-10);
fprintf('gen_re: %.5f %.5f %.5f\n', dn(1), dn(2), dn(3));

% Also verify poly, nextpow2, and inputname match GNU Octave
p = poly([1, 2, 3]);
fprintf('poly_roots: %.1f %.1f %.1f %.1f\n', p(1), p(2), p(3), p(4));
pm = poly([2, 1; 0, 3]);
fprintf('poly_mat: %.1f %.1f %.1f\n', pm(1), pm(2), pm(3));
np = nextpow2([0, 1, 2, 3, 4, 5, 8, 9]);
fprintf('nextpow2: %d %d %d %d %d %d %d %d\n', np);

function s = show_inname(a, b)
  s = [inputname(1), '|', inputname(2)];
end
alpha = 1;
fprintf('inputname: %s\n', show_inname(alpha, alpha + 1));
