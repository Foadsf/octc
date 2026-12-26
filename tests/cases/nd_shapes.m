% Shape functions on arrays with more than two dimensions, and reshaping them to two.
A = reshape (1:3, 1, 1, 3); B = zeros (2, 3, 4); D = zeros (2, 1, 3);
disp ([rows(B) columns(B) numel(B) ndims(B)]); disp ([isvector(A) isrow(A) iscolumn(A) isscalar(A) issquare(zeros(2,2,2)) ismatrix(A)]);
disp ([isrow(D) isvector(D) isvector(zeros(1,3,1)) issquare(zeros(2,1,2))]);
r = reshape (A, 1, 3), size (r), r = reshape (A, 3, []), r = reshape (A, [1 3]); size (r), r = reshape (D, 2, 3); size (r), r = reshape (D, 2, []); size (r)
r = A(:).'; size (r), r = squeeze (A), size (squeeze (D)), size (A(:, :)), size (D(:, :)), r = vec (A); size (r)
size (permute (A, [1 3 2])), size (sum (A, 3)), size (A(1, 1:3)), size (D(1:2, 1:3)), size (D(:, 2)), size (double (A)), size (cat (3, 1, 2)(:, :))
C = num2cell (A); size (C), size (reshape (C, 1, 3)), s = struct ('a', C); size (s), size (reshape (s, 1, 3))
x = A; x(:) = 5; size (x), size (horzcat (A, A)), 0;
