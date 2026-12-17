* est_check.do: the regressions est.cz is meant to reproduce, run in Stata.
*
* est.cz follows Stata's conventions (regress, newey, ivregress 2sls, ml).
* They were taken from the manuals and checked against formulas written
* out in tests/ref_est.py; the project's sessions have no Stata. This file
* is the check against Stata itself. Its first run (2026-12-17) confirmed
* every convention but one, the cluster factor of ivregress with small,
* corrected in 0.2.7. In Stata, from tests/stata:
*
*     do est_check.do
*
* It writes est_check_stata.txt. Then, from the repository:
*
*     ./cozy tests/stata/est_check.cz > cozy.txt
*     python3 tests/stata/compare.py tests/stata/est_check_stata.txt cozy.txt
*
* Commit est_check_stata.txt: tests/ref_est.py compares with it whenever it
* is there.
version 14
clear all
* asdouble: without it Stata holds the columns as float (set type's default), and its numbers
* are those of the rounded data: the first run of this file differed from est.cz in the eighth
* digit on 52 numbers (est_check_stata_float.txt)
import delimited using est_check.csv, clear asdouble
tsset t

capture program drop putres
program define putres
    args fh name
    local j = 0
    foreach v in x1 x2 _cons {
        local ++j
        file write `fh' "`name' b `j' " %20.12e (_b[`v']) _n
        file write `fh' "`name' se `j' " %20.12e (_se[`v']) _n
    }
end

tempname fh
file open `fh' using est_check_stata.txt, write replace text

regress y x1 x2
putres `fh' regress
regress y x1 x2, vce(robust)
putres `fh' regress_robust
regress y x1 x2, vce(hc2)
putres `fh' regress_hc2
regress y x1 x2, vce(hc3)
putres `fh' regress_hc3
regress y x1 x2, vce(cluster g)
putres `fh' regress_cluster
newey y x1 x2, lag(3)
putres `fh' newey3

ivregress 2sls y x1 (x2 = z1 z2)
putres `fh' iv
file write `fh' "iv rmse 1 " %20.12e (e(rmse)) _n
estat overid
file write `fh' "iv sargan 1 " %20.12e (r(sargan)) _n
estat firststage
matrix fs = r(singleresults)
file write `fh' "iv firstF 1 " %20.12e (fs[1, 4]) _n
ivregress 2sls y x1 (x2 = z1 z2), small
putres `fh' iv_small
file write `fh' "iv_small rmse 1 " %20.12e (e(rmse)) _n
ivregress 2sls y x1 (x2 = z1 z2), vce(robust)
putres `fh' iv_robust
ivregress 2sls y x1 (x2 = z1 z2), vce(robust) small
putres `fh' iv_robust_small
ivregress 2sls y x1 (x2 = z1 z2), vce(cluster g)
putres `fh' iv_cluster
ivregress 2sls y x1 (x2 = z1 z2), vce(cluster g) small
putres `fh' iv_cluster_small
ivregress 2sls y x1 (x2 = z1 z2), vce(hac bartlett 3)
putres `fh' iv_hac3
ivregress 2sls y x1 (x2 = z1 z2), vce(hac bartlett 3) small
putres `fh' iv_hac3_small

probit d x1 x2
putres `fh' probit
file write `fh' "probit ll 1 " %20.12e (e(ll)) _n
probit d x1 x2, vce(robust)
putres `fh' probit_robust

file close `fh'
