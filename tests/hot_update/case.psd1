# 每个外部样本来自固定的正式版本，下载后复核字节。
@{
    Module = 'org.loom.ai.compaction'
    Asset = 'loom_ai_compaction.pluginpkg'
    Version = '0.6.2'
    Manifest = $true
    ContractsVariable = 'LOOM_AI_CONTRACTS'
    TestTarget = 'loom_ai_compaction_test'
    Samples = @(
        @{
            Name = 'first'
            Repository = 'Loom-AI-Compaction'
            Version = '0.6.1'
            Asset = 'loom_ai_compaction.pluginpkg'
            Sha256 = '0e00043a91a988291c725dd205ffbda4fdfe1e92cbddc7c0f578a2abc8c4a8ca'
        },
        @{
            Name = 'old'
            Repository = 'Loom-AI-Compaction'
            Version = '0.6.0'
            Asset = 'loom_ai_compaction.pluginpkg'
            Sha256 = 'ed3f0471e13719f806078193f5ad922e2e63cda52a971aa6c30c38c3384cb2b8'
        },
        @{
            Name = 'session'
            Repository = 'Loom-AI-Session'
            Version = '0.14.0'
            Asset = 'loom_ai_session.pluginpkg'
            Sha256 = '0ff258b796d7d70771a59c3abaf6b5676139294ef9e9754e58ad9f39f4d7914b'
        }
    )
}
