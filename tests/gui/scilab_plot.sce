// Scilab plotting through the octc graphics runtime: draws a figure, writes it as PNG and checks the file
x = linspace(0, 2 * %pi, 60);
scf(0);
clf();
subplot(2, 2, 1);
plot(x, sin(x), "r--");
plot(x, cos(x), "b");
xtitle("Two curves", "x", "y");
legend(["sin" "cos"], "in_lower_left");
xgrid();
subplot(2, 2, 2);
plot2d(x', [sin(x') sin(2 * x')], style=[2 5]);
subplot(2, 2, 3);
histplot(5, [1 2 2 3 3 3 4 4 5]);
title("histplot");
subplot(2, 2, 4);
t = linspace(-2, 2, 20);
deff("z=f(x,y)", "z=exp(-x^2-y^2)");
plot3d(t, t, f);
name = "scilab_plot_out.png";
xs2png(gcf(), name);
close();
fd = mopen(name, "rb");
head = mget(8, "uc", fd);
mclose(fd);
assert_checkequal(double(head), [137 80 78 71 13 10 26 10]);
assert_checktrue(fileinfo(name)(1) > 5000);
if getenv("KEEP_PNG", "") == "" then mdelete(name); end
mprintf("PASS: scilab_plot\n");
