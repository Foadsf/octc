% digits of sums, means and linspace; dot products against an exact value
1;
function h(v), printf("%s ",num2hex(double(v))'); printf("\n"); end
x = mod ((1:5000) * 0.6180339887498949, 1) - 0.3; y = single (x);
h (sum (x)); h (mean (x)); h (sum (y)); h (mean (y)); h (prod (1 + y(1:200))); h (sumsq (y)); h (cumsum (y)(end)); h (cumprod (1 + y(1:100))(end)); h (mean ([1e308 1e308]));
h (sum ([1 1e100 1 -1e100], "extra"));
z = linspace (-0.7, 0.9, 7); h (z); h (linspace (-1, 1, 5)); h (linspace (0.1, 0.3, 4)); h (linspace (1, 2, 1)); h (linspace (3, 3, 3));
n = 1:3000; a = 2 .^ mod (n, 20); b = n - 1500; e = sum (a .* b);  % all exact
disp ([dot(a, b) == e, a * b' == e, a(:)' * b(:) == e, b(:)' * a(:) == e, a(:)' * a(:) == sum(a .^ 2)]);
for n = [1:20 31:34 47:49 383:386 767:769], u = x(1:n)'; w = x(n+1:2*n)'; r = sum (u .* w, "extra"); t = [dot(u,w), u'*w, w'*u]; if any (abs (t - r) > n * eps) || u'*w != w'*u, disp (n), end, end
disp (dot ([1 2;3 4], [5 6;7 8])); disp (dot (zeros (0,1), zeros (0,1))); disp (class (single ([1 2]) * [3;4]));
