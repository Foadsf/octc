% Generic conformance tests for stdlib scientific, tabular/XLSX, control, and filter builtins.
% octc-only: uses functions Octave does not have, so --regen keeps the checked-in expectation

% 1. contains
assert(contains('hello world', 'world') == true);
assert(contains('hello world', 'WORLD') == false);
assert(contains('hello world', 'WORLD', 'IgnoreCase', true) == true);
cc = contains({'Alpha', 'Beta', 'Gamma'}, {'bet', 'gam'}, 'IgnoreCase', true);
fprintf('contains: %d %d %d\n', cc(1), cc(2), cc(3));

% 2. medfilt2
M = [1 2 3 4; 5 100 7 8; 9 10 11 12; 13 14 15 16];
Mz = medfilt2(M, [3 3], 'zeros');
Ms = medfilt2(M, [3 3], 'symmetric');
fprintf('medfilt2: %g %g %g\n', Mz(1,1), Ms(1,1), Ms(2,2));
Mnan = M; Mnan(2,2) = NaN;
Mo = medfilt2(Mnan, [3 3], 'symmetric', 'omitnan');
fprintf('medfilt2_omitnan: %g\n', Mo(2,2));

% 3. hann
hs = hann(5, 'symmetric');
hp = hann(4, 'periodic');
fprintf('hann: %.4f %.4f %.4f | %.4f %.4f\n', hs(1), hs(3), hs(5), hp(1), hp(3));

% 4. lsqnonlin + optimoptions (bounded nonlinear least-squares)
t = linspace(0, 5, 51)';
y = 1.5 + 2.0 * exp(-0.8 * t);
opts = optimoptions('lsqnonlin', 'Display', 'off', 'MaxIterations', 200, ...
                    'FunctionTolerance', 1e-10, 'StepTolerance', 1e-10, ...
                    'FiniteDifferenceType', 'central');
[xfit, resnorm, ~, flag, out] = lsqnonlin(@(p) (p(1) + p(2)*exp(-p(3)*t)) - y, ...
                                          [0.5, 1.0, 0.2], [0, 0, 0.01], [10, 10, 10], opts);
fprintf('lsqnonlin: %.4f %.4f %.4f ok=%d\n', xfit(1), xfit(2), xfit(3), resnorm < 1e-10 && flag > 0 && out.niter > 0);

% 5. ksdensity (direct and binned)
rand('state', 7); randn('state', 7);
xs = randn(200, 1);
[f1, xi1, bw1] = ksdensity(xs, linspace(-4, 4, 201));
area1 = trapz(xi1, f1);
xl = randn(4000, 1);
[f2, xi2, bw2] = ksdensity(xl, linspace(-4, 4, 401));
area2 = trapz(xi2, f2);
fprintf('ksdensity: %d %d\n', abs(area1 - 1) < 0.02 && bw1 > 0, abs(area2 - 1) < 0.02 && bw2 > 0);

% 6. scatteredInterpolant
[Xg, Yg] = meshgrid(1:10, 1:10);
Zg = 3 * Xg - 2 * Yg + 7;
mask = true(size(Zg)); mask(5, 5) = false; mask(1, 1) = false;
F = scatteredInterpolant(Xg(mask), Yg(mask), Zg(mask), 'natural', 'nearest');
Zq = F(Xg, Yg);
fprintf('scatteredInterpolant: %d %d\n', abs(Zq(5, 5) - Zg(5, 5)) < 1e-10, isfinite(Zq(1, 1)));

% 7. table + writetable + sheetnames + readcell + readmatrix + readtable (multi-sheet .xlsx + .csv)
xf = [tempname(), '.xlsx'];
cf = [tempname(), '.csv'];
Name = {'r1'; 'r2'; 'r3'};
ValA = [10; 20; 30];
ValB = [1.5; 2.5; 3.5];
T = table(Name, ValA, ValB);
assert(all(size(T) == [3, 3]) && height(T) == 3 && width(T) == 3);
assert(strcmp(T.Properties.VariableNames{2}, 'ValA'));
subM = T{:, 2:end};
writetable(T, xf, 'Sheet', 'First');
T2 = table([1; 2], [3; 4], 'VariableNames', {'Col_X', 'Col_Y'});
writetable(T2, xf, 'Sheet', 'Second');
sh = sheetnames(xf);
Tr = readtable(xf, 'Sheet', 'Second');
Mr = readmatrix(xf, 'Sheet', 'Second');
writetable(T2, cf);
Mc = readmatrix(cf);
delete(xf); delete(cf);
fprintf('xlsx_table: %d %d %d %.1f %.1f\n', numel(sh), strcmp(sh{2}, 'Second'), height(Tr), subM(2, 2), Mr(2, 2) + Mc(1, 1));

% 8. Control transfer functions: tf, MIMO inv, minreal, freqresp
s = tf('s');
G = [1 / (s + 1), 0; 1 / (s + 2), 1 / (s + 3)];
Gi = inv(G);
I2 = minreal(G * Gi);
w = [0.1, 1.0, 10.0];
H = freqresp(I2, w);
err_tf = 0;
for k = 1:numel(w)
  err_tf = max(err_tf, norm(H(:, :, k) - eye(2), 'fro'));
end
Gcancel = minreal((s + 2) / ((s + 2) * (s + 5)));
Hc = squeeze(freqresp(Gcancel, w));
Href = 1 ./ (1i * w(:) + 5);
fprintf('tf_mimo: %d %d\n', err_tf < 1e-8, max(abs(Hc - Href)) < 1e-10);
