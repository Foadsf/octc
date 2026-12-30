% NA keeps its name in output, files and arithmetic; clear next to load
x=NA
printf(".\n"); x=[1 NA 3]
printf(".\n"); x=[1.5 NA NaN Inf]
printf(".\n"); disp(NA); disp([NA 1]); disp([NA;NaN])
printf(".\n"); printf("%d %g %5.1f|%s|%-5d|%x\n",NA,NA,NA,NA,NA,NA)
printf(".\n"); num2str(NA), num2str([1 NA]), num2str([1.5 NA]), mat2str([NA 1])
printf(".\n"); isna([NA NaN 1]), isnan(NA), x=NA+1; isna(x), x=single(NA); isna(x), x
printf(".\n"); x={NA,[1 NA]}, s.a=NA
printf(".\n"); x=max([NA 1]), x=sum([NA 1]), x=NA*2, x=-NA
printf(".\n"); f=[tempname() ".txt"]; x=[NA NaN 1]; save("-text",f,"x"); disp(strtrim(fileread(f)(end-14:end))); clear x; load(f); isna(x), delete(f);
printf(".\n"); jsonencode([NA 1]), int32(NA), NA==NA
