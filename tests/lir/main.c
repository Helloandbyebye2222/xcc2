/* SPDX-License-Identifier: MIT */
#include "test.h"
#include "arena.h"
#include <stdio.h>

int main(void)
{
    LirTestCase cases[] = {
        {"pool-stable-addresses",test_pool_stable_addresses}, {"pool-truncate-reuse",test_pool_truncate_reuse},
        {"symtab-shadowing",test_symtab_shadowing}, {"symtab-nested-scopes",test_symtab_nested_scopes},
        {"symtab-many-names",test_symtab_many_names},
        {"ivset-random",test_ivset_random}, {"ivset-closed-ends",test_ivset_closed_ends},
        {"algebraic-identities",test_algebraic_identities}, {"algebraic-annihilators",test_algebraic_annihilators},
        {"algebraic-safety",test_algebraic_safety}, {"strength-mul-pow2",test_strength_mul_pow2},
        {"strength-signed-divmod",test_strength_signed_divmod}, {"strength-unsigned-rejections",test_strength_unsigned_and_rejections},
        {"dce-dead-chain",test_dce_dead_chain},
        {"dce-live-phi",test_dce_live_phi}, {"dce-effect-roots",test_dce_effect_roots},
        {"licm-simple",test_licm_simple}, {"licm-transitive",test_licm_transitive},
        {"licm-variant",test_licm_variant}, {"licm-safety",test_licm_unsafe_and_no_preheader},
        {"mem2reg-straight",test_mem2reg_straight}, {"mem2reg-diamond",test_mem2reg_diamond},
        {"mem2reg-i32-phi",test_mem2reg_i32_phi}, {"mem2reg-loop",test_mem2reg_loop},
        {"mem2reg-float",test_mem2reg_float}, {"mem2reg-f80",test_mem2reg_f80},
        {"mem2reg-rejections",test_mem2reg_rejections},
        {"mem2reg-many-slots",test_mem2reg_many_slots}, {"mem2reg-interior-access",test_mem2reg_interior_access},
        {"copy-prop-f80-chain",test_copy_prop_f80_chain},
        {"copy-prop-f80-self-move",test_copy_prop_f80_self_move},
        {"cfg-simplify-forwarding",test_cfg_simplify_forwarding},
        {"cfg-simplify-merge-unreachable",test_cfg_simplify_merge_unreachable},
        {"dom-chk-sparse",test_dom_chk_sparse},
        {"regalloc-two-address-affinity",test_regalloc_two_address_affinity},
        {"emit-direct-register-store",test_emit_direct_register_store},
        {"i32-spill-slots",test_i32_spill_slots},
        {"emit-i32-spills",test_emit_i32_spills},
        {"long-double-type-foundation",test_long_double_type_foundation},
        {"x87-runtime",test_x87_runtime},
    };
    int failed=0, n=(int)(sizeof(cases)/sizeof(cases[0]));
    for(int i=0;i<n;i++) {
        lir_test_failed=0; lir_test_fn=NULL; cases[i].fn();
        if(lir_test_failed) { printf("FAIL lir/%s\n",cases[i].name); if(lir_test_fn) lir_dump_fn(lir_test_fn,stderr); failed++; }
        else printf("ok   lir/%s\n",cases[i].name);
        arena_free_all();
    }
    printf("----\n%d passed, %d failed\n",n-failed,failed);
    return failed != 0;
}
